// 23.8, syntax 23-8: the kinds of item that can follow the module name.
module child;
  initial begin
    #1;
    $display("variable %0d", mid.v);
    $display("net %0d", mid.n);
    $display("parameter %0d", mid.P);
    $display("port %0d", mid.in);
    mid.t(6);
    $display("function after task %0d", mid.f(1));
  end
endmodule

module mid #(parameter int P = 0) (input logic [3:0] in);
  int v = 1;
  wire [3:0] n = 2;
  child c();

  task t(input int x);
    v = x;
  endtask

  function int f(input int x);
    return v + x;
  endfunction
endmodule

module top;
  wire [3:0] four = 4;
  mid #(3) m(four);
endmodule
