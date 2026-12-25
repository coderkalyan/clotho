// %d follows the signedness of the expression; the other radices show the
// bits, never a minus sign.
module top;
  logic signed [7:0] s = -8'sd5;
  logic        [7:0] u = 8'hfb;
  longint            m = 64'sh8000_0000_0000_0000;
  initial begin
    $display(":%0d:%6d:", s, s);
    $display(":%0d:", u);
    $display(":%h:%0b:", s, s);
    $display(":%0d:", m);
  end
endmodule
