// 20.6.1 g, h: ranges are written as unsized decimal numbers, however the source
// writes them, without a space before them. A vector that matches a type with a
// predefined width keeps its own name.
module top;
  localparam int P = 8;
  bit [4'h9:1'b1]     a;
  bit [P+1:P-7]       b;
  bit [0:3]           c;
  bit [-1:4]          d;
  bit signed [7:0]    e;
  logic signed [31:0] f;
  initial begin
    $display("based: %s", $typename(a));
    $display("computed: %s", $typename(b));
    $display("ascending: %s", $typename(c));
    $display("negative: %s", $typename(d));
    $display("like byte: %s", $typename(e));
    $display("like integer: %s", $typename(f));
  end
endmodule
