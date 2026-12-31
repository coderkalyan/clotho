// r[p].v[q] is the argument r[1].v[0] only when both indices match.
module index_on_both_sides_of_member;
  typedef struct {
    int v[2];
  } row_t;

  row_t r[2];
  int ok;

  initial
    for (int p = 0; p < 2; p++)
      for (int q = 0; q < 2; q++) begin
        r[0].v[0] = 10;
        r[0].v[1] = 12;
        r[1].v[0] = 25;
        r[1].v[1] = 14;
        ok = std::randomize(r[1].v[0]) with {
          r[1].v[0] inside {[0:50]};
          r[1].v[0] + r[p].v[q] == 40;
        };
        $display("p=%0d q=%0d ok=%0d r=%0d %0d %0d %0d", p, q, ok,
                 r[0].v[0], r[0].v[1], r[1].v[0], r[1].v[1]);
      end
endmodule
