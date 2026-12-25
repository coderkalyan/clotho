// 7.2.1: packed structures compare as vectors, also with a literal, with a
// structure of another layout, and with relational operators.
module t;
  struct packed {
    logic [3:0] a;
    logic [7:0] b;
  } x;
  struct packed {
    logic [7:0] b;
    logic [3:0] a;
  } y;

  initial begin
    x.a = 4'h1;
    x.b = 8'h23;
    y.b = 8'h12;
    y.a = 4'h3;
    $display("%b %b", x == y, x == 12'h123);
    x.b = 8'h00;
    y.b = 8'h0F;
    y.a = 4'hF;
    $display("%b %b", x > y, x == y);
  end
endmodule
