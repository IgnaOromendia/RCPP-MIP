#ifndef CPLEXSOLVER_H
#define CPLEXSOLVER_H

#include <ConstraintSetter.hpp>
#include <ilcplex/ilocplex.h>
#include <string>
#include <utility>
#include <vector>

typedef IloArray<IloNumVarArray> VariableMatrix;

struct CPLEXSolveResult {
    bool has_solution = false;
    IloAlgorithm::Status status = IloAlgorithm::Unknown;
    double relative_gap = 0.0;
};

class CPLEXSolver {
public:
    CPLEXSolver();
    virtual ~CPLEXSolver() = default;
    CPLEXSolver(const CPLEXSolver&) = delete;
    CPLEXSolver& operator=(const CPLEXSolver&) = delete;
    CPLEXSolver(CPLEXSolver&&) = delete;
    CPLEXSolver& operator=(CPLEXSolver&&) = delete;

    void set_emphasis(int value);
    void set_time_limit(double limit);

    void generate_MIP();
    CPLEXSolveResult solve(double gapTolerance = 0);

protected:
    struct VariableBounds {
        IloNumVar variable;
        IloNum lower;
        IloNum upper;
    };

    IloNumVarArray create_variable_array(IloInt size, IloNum lb, IloNum ub, IloNumVar::Type type);
    VariableMatrix create_varaible_matrix(IloInt size);

    void set_variable_name(IloNumVar variable, const std::string& name);
    std::pair<IloNum, IloNum> get_variable_bounds(IloNumVar variable) const;
    void set_variable_bounds(IloNumVar variable, IloNum lb, IloNum ub);
    void fix_variable(IloNumVar variable, IloNum value);
    void fix_and_save_bounds(IloNumVar variable, IloNum value, std::vector<VariableBounds>& original_bounds);
    void restore_bounds(const std::vector<VariableBounds>& original_bounds);

    IloExpr create_expression();
    void add_constraint(IloNum lhs, IloExpr& expression, IloNum rhs, const std::string& name);
    void add_minimization_objective(const IloExpr& expression);
    void addWarmStart(const IloNumVarArray& variables,
                      const IloNumArray& values,
                      const std::string& name = "warm-start");
    void ensure_model_extracted();
    void set_gap_tolerance(double gapTolerance);
    IloAlgorithm::Status get_status() const;
    IloNum get_value(IloNumVar variable) const;
    IloNum get_objective_value() const;
    int get_mip_start_count() const;
    std::string get_mip_start_name(int index);

    virtual void invalidate_result();
    virtual void generate_variables();
    virtual void generate_constraints();
    virtual void set_objective() = 0;
    virtual void generate_warm_start();

    // Owns the environment even if construction of a later member fails.
    class Environment {
    public:
        Environment() = default;
        ~Environment() noexcept { _handle.end(); }
        Environment(const Environment&) = delete;
        Environment& operator=(const Environment&) = delete;
        Environment(Environment&&) = delete;
        Environment& operator=(Environment&&) = delete;
        IloEnv& get() noexcept { return _handle; }
    private:
        IloEnv _handle;
    };

    // Destroy the environment last, after the derived class and Concert handles.
    Environment _environment;
    IloEnv& _env;
    IloModel _model;
    IloCplex _solver;
    bool _model_extracted = false;

private:
    ConstraintSetter _constraint_setter{_env, _model};
};

#endif
