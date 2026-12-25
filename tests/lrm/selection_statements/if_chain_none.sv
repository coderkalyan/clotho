// 12.4.1: with no true condition the last else executes, and without a last
// else nothing does.
module top;
  int v = 3;

  initial begin
    if (v == 1)      $display("first: 1");
    else if (v == 2) $display("first: 2");
    else             $display("first: else");

    if (v == 1)      $display("second: 1");
    else if (v == 2) $display("second: 2");
    $display("done");
  end
endmodule
