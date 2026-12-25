// 5.7.1: size, base format and digits are separate tokens; white space, which
// includes newlines (5.3), may stand between them.
module t;
  logic [7:0] v;
  initial begin
    $display("both gaps %b", 5 'D 3);
    $display("after base %0h", 'h 837FF);
    $display("before base %b", 4 'shf);
    v = 8
        'h
        5a;
    $display("newlines %h", v);
  end
endmodule
