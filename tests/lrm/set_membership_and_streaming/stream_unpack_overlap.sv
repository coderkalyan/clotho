// Ruling on 11.4.14.4: a range sees the new value of a part that overlaps an operand before it.
// v keeps its old high half. The members of a packed union share their bits (7.3.1).
module stream_unpack_overlap;
  typedef struct packed {
    bit [3:0] hi;
    bit [3:0] lo;
  } halves_t;

  typedef union packed {
    bit [7:0] w;
    halves_t  p;
  } both_t;

  bit [7:0] v;
  both_t    u;
  bit [7:0] f[0:3];
  bit [7:0] g[0:3];

  initial begin
    v = 8'h13;
    {>>{v[3:0], f with [v - 8'h10]}} = 12'h2_A1;
    $display("v=%h f=%h %h %h %h", v, f[0], f[1], f[2], f[3]);

    u.w = 8'h00;
    {>>{u.w, g with [u.p.lo]}} = 16'h31_B1;
    $display("u=%h g=%h %h %h %h", u.w, g[0], g[1], g[2], g[3]);
  end
endmodule
