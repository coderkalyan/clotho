// 5.9.1, Table 5-1: each of these escape sequences is the one character listed.
module t;
  logic [15:0] v;
  initial begin
    v = "\n";
    $display("n %h", v);
    v = "\t";
    $display("t %h", v);
    v = "\\";
    $display("backslash %h", v);
    v = "\"";
    $display("quote %h", v);
    v = "\v";
    $display("v %h", v);
    v = "\f";
    $display("f %h", v);
    v = "\a";
    $display("a %h", v);
  end
endmodule
