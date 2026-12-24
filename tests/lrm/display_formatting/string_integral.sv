// %s reads a vector as characters from its right end and never prints the
// leading zeros, also when the width is not a multiple of 8.
module top;
  logic [8*14:1] v = "Hello world";
  logic [14:0]   n = 15'h6869;
  string         s = "";
  initial begin
    $display(":%s:", v);
    $display(":%s:", n);
    $display(":%s:", 101);
    $display(":%s:", s);
  end
endmodule
