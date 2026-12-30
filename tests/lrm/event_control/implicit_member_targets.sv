// 9.4.2.2: @* waits for what the statement reads, and a member that is only assigned is not read.
module top;
  typedef struct { logic [7:0] f, g; } unpacked_t;
  typedef struct packed { logic [7:0] x, y; } packed_t;
  logic [7:0] c, d, h;
  logic [15:0] y = 0;
  unpacked_t s;
  packed_t p;
  always @* {>>{c, d}} = y;
  always @* s.f = y[7:0];
  always @* p.x = y[7:0];
  always @* h = s.g;
  initial begin
    #5 y = 16'h0102;
    #5 c = 7;
    s.f = 7;
    p.x = 7;
    #1 $display("targets %0d %0d %0d", c, s.f, p.x);
    s.g = 9;
    #1 $display("read %0d", h);
  end
endmodule
