// 13.4.3: the constraints on constant functions do not apply to functions that
// are only called in simulation. Each function here breaks one of them.
module top;
  localparam int K = 4;
  int v = 3;
  int q, o, r;

  function int variable();
    return v;
  endfunction

  function int hierarchical();
    return top.K;
  endfunction

  function int calls_nonconstant();
    return variable() + 1;
  endfunction

  function int three();
    return 3;
  endfunction

  function int constant_context();
    localparam int L = three();
    return L;
  endfunction

  function int schedules();
    q <= 7;
    return 5;
  endfunction

  function int forks();
    fork
      #1 $display("forked process %0d", q);
    join_none
    return 6;
  endfunction

  function int output_argument(output int a);
    a = 8;
    return 9;
  endfunction

  function int default_argument(int a = v);
    return a;
  endfunction

  function int random_number();
    return $urandom() & 0;
  endfunction

  initial begin
    $display("variable %0d", variable());
    $display("hierarchical %0d", hierarchical());
    $display("calls nonconstant %0d", calls_nonconstant());
    $display("constant context %0d", constant_context());
    $display("schedules %0d", schedules());
    $display("forks %0d", forks());
    r = output_argument(o);
    $display("output argument %0d %0d", r, o);
    $display("default argument %0d", default_argument());
    $display("random number %0d", random_number());
  end
endmodule
