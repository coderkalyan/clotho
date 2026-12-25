// 16.12.22, F.5.2: a sequence is nondegenerate because of its form, whatever
// the values of its expressions, so a constant 0 is legal as a property and
// simply fails (16.12.16 uses it so).
module top;
  bit clk, start, a;
  int f_zero, f_concatenation;

  assert property (@(posedge clk) start |-> 1'b0) else f_zero++;
  assert property (@(posedge clk) start |-> a ##1 1'b0) else f_concatenation++;

  initial begin
    a = 1;
    for (int i = 0; i < 3; i++) begin
      start = (i == 0);
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("failures: zero=%0d concatenation=%0d", f_zero, f_concatenation);
    $finish;
  end
endmodule
