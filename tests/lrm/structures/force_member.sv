// 10.6.2: forcing a member of an unpacked structure holds that member only.
module t;
  struct {
    logic [3:0] a;
    logic [3:0] b;
  } s;

  initial begin
    s.a = 4'h1;
    s.b = 4'h2;
    force s.a = 4'hF;
    s.a = 4'h3;
    s.b = 4'h4;
    #1 $display("%h %h", s.a, s.b);
    release s.a;
    $display("%h", s.a);
    s.a = 4'h5;
    $display("%h", s.a);
  end
endmodule
