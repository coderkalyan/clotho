// 11.4.6: x and z bits of the left operand are not wildcards; against a known
// bit they make the result x unless another bit settles it.
module t;
  logic [3:0] l, r;
  initial begin
    l = 4'b1x10; r = 4'b1010;
    $display("1x10 1010: ==? %b !=? %b", l ==? r, l !=? r);
    l = 4'b1z10; r = 4'b1010;
    $display("1z10 1010: ==? %b !=? %b", l ==? r, l !=? r);
    l = 4'b1x10; r = 4'b0010;
    $display("1x10 0010: ==? %b !=? %b", l ==? r, l !=? r);
  end
endmodule
