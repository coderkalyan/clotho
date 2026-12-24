// 11.2.2, 11.4.5: unpacked structures of one type can be compared as a whole. An x
// bit makes the result x unless another member differs.
module t;
  typedef struct {
    byte a;
    int b[2];
    logic [2:0] c;
    string s;
    real r;
  } s_t;
  s_t s1, s2;
  initial begin
    s1.a = 8'd1; s1.b[0] = 3; s1.b[1] = 4; s1.c = 3'd5; s1.s = "ab"; s1.r = 1.25;
    s2.a = 8'd1; s2.b[0] = 3; s2.b[1] = 4; s2.c = 3'd5; s2.s = "ab"; s2.r = 1.25;
    $display("equal: == %b != %b", s1 == s2, s1 != s2);
    s2.c = 3'd6;
    $display("vector member differs: == %b != %b", s1 == s2, s1 != s2);
    s2.c = 3'd5;
    s2.b[1] = 7;
    $display("array member differs: == %b != %b", s1 == s2, s1 != s2);
    s2.b[1] = 4;
    s2.r = 1.0;
    $display("real member differs: == %b != %b", s1 == s2, s1 != s2);
    s2.r = 1.25;
    s2.c = 3'bxxx;
    $display("vector member x: == %b != %b", s1 == s2, s1 != s2);
    s2.s = "cd";
    $display("vector member x, string differs: == %b != %b", s1 == s2, s1 != s2);
  end
endmodule
