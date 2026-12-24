// 13.4.1: a cast to void discards the result of a system function without a
// warning, also when the call is a constant expression.
module top;
  initial begin
    void'($clog2(10));
    void'($sqrt(4.0));
    void'($countones(5));
    $display("done");
  end
endmodule
