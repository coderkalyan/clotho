// 11.10: any operator takes a string literal, and treats the whole string as one
// number: the carry crosses from one character to the next.
module t;
  logic [15:0] v;
  initial begin
    v = "A\xff" + 16'd1;
    $display("add %h", v);
    v = "ab" & 16'hff0f;
    $display("and %h", v);
    $display("equal %b", "AB" == 16'h4142);
  end
endmodule
