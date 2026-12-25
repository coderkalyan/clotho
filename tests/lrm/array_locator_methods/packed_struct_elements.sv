// A packed structure is integral: its members can be selected and max needs no with
// clause (7.12.1, 7.2.1).
module top;
  typedef struct packed {
    byte red;
    byte green;
    byte blue;
  } rgb_t;
  rgb_t q[$] = '{'{1, 9, 3}, '{7, 2, 4}, '{2, 8, 9}};
  rgb_t r[$];
  initial begin
    r = q.find(c) with (c.red > 3);
    $display("find: size %0d green %0d", r.size(), r[0].green);
    r = q.max();
    $display("max: %0d %0d %0d", r[0].red, r[0].green, r[0].blue);
  end
endmodule
