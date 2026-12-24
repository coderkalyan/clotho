// 16.12.22 b: the antecedent of |-> may admit an empty match as long as it also
// admits a nonempty one. The empty match does not trigger the consequent.
module top;
  bit clk, a, b;
  int fail;

  assert property (@(posedge clk) a[*0:1] |-> b) else fail++;

  // Three ticks with a and b constant, each of which starts an attempt.
  task run(string what, bit a_value, bit b_value);
    fail = 0;
    a = a_value;
    b = b_value;
    repeat (3) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s: fail=%0d", what, fail);
  endtask

  initial begin
    run("only the empty match, b low", 1'b0, 1'b0);
    run("a nonempty match, b low", 1'b1, 1'b0);
    run("a nonempty match, b high", 1'b1, 1'b1);
    $finish;
  end
endmodule
