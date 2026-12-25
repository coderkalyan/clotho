package p;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
endpackage

module child #(parameter int K = 1);
  import p::*;
  vint_t v;

  initial begin
    v = tagged Valid K;
    if (v matches tagged Valid .n) begin
      #n $display("instance %0d", n);
    end
  end
endmodule

module test;
  import p::*;
  vint_t two = tagged Valid 2;
  vint_t one = tagged Valid 1;

  task automatic show(vint_t v);
    if (v matches tagged Valid .n) begin
      #n $display("task %0d", n);
    end
  endtask

  child #(4) c4 ();
  child #(3) c3 ();

  initial
    fork
      show(two);
      show(one);
    join
endmodule
