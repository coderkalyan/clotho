// 11.4.14.1: an associative array in a struct is streamed in index order, before the members after it.
module top;
  struct {
    byte aa [string];
    byte b;
  } s;
  logic [23:0] v;
  initial begin
    s.aa["b"] = 8'h22;
    s.aa["a"] = 8'h11;
    s.b = 8'h33;
    v = {>>{s}};
    $display("%h", v);
  end
endmodule
