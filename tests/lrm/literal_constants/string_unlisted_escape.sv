// 5.9.1: an escaped character that is not in Table 5-1 is that character. \b and
// \r are escapes in C but not here, and \N is not \n.
module t;
  logic [15:0] v;
  initial begin
    v = "\b";
    $display("b %h", v);
    v = "\r";
    $display("r %h", v);
    v = "\N";
    $display("N %h", v);
  end
endmodule
