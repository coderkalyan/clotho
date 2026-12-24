// 16.4, 16.4.1: without an else clause the implied $error is what is pending. Flushed at
// time 1, it reports nothing. A cover with no pass statement never does.
module top;
  bit a, b;
  always_comb begin
    a1: assert #0 (a == b);
    a2: assert final (a == b);
    c1: cover #0 (a == b);
  end
  initial begin
    #1 a = 1;
    b <= 1;
    #1 $display("done");
    $finish;
  end
endmodule
