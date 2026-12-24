// 13.3.1: a static package task has one set of arguments, shared by calls that overlap in time.
package p;
  task hold(input int v);
    #2 $display("held %0d", v);
  endtask
endpackage

module caller #(parameter int N = 1);
  initial begin
    #N;
    p::hold(N);
  end
endmodule

module top;
  caller #(1) u1();
  caller #(2) u2();
endmodule
