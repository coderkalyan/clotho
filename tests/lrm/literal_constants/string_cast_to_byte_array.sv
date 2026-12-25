// 5.9: a cast of a string literal to an unpacked array type follows the rules of
// the assignment: left-justified, and the size may differ.
module t;
  typedef byte bytes_t [0:2];
  bytes_t a;
  initial begin
    a = bytes_t'("hello");
    $display("%h %h %h", a[0], a[1], a[2]);
  end
endmodule
