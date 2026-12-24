// 11.10.3: "" is equivalent to "\0": one character with the value zero, which is
// not the string "0".
module t;
  logic [23:0] v;
  initial begin
    $display("bits %0d", $bits(""));
    $display("zero %b", "" == 8'h00);
    $display("digit %b", "" == "0");
    v = {"A", "", "B"};
    $display("joined %h", v);
    v = "";
    $display("assigned %h", v);
  end
endmodule
