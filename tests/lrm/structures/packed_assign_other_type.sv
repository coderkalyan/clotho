// 7.2.1, 6.22.3: assigning one packed structure type to another copies the
// vector, not the members of the same name.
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
    y = x;
    $display("%h %h", y.a, y.b);
  end
endmodule
