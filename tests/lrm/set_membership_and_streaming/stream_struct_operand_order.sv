// 11.4.14.1: struct members are streamed in declaration order, descending into aggregates.
module top;
  struct {
    byte a;
    shortint b;
    byte c [2];
  } s;
  logic [39:0] r;
  initial begin
    s.a = 8'h11;
    s.b = 16'h2233;
    s.c[0] = 8'h44;
    s.c[1] = 8'h55;
    r = {>>{s}};
    $display("%h", r);
  end
endmodule
