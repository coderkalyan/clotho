// 7.5, 7.5.1: a dynamic array member of a structure, and of the structure elements of a
// dynamic array, is a target of new[] and survives a resize of the outer array.
module test;
  typedef struct {
    int id;
    int v[];
  } rec_t;
  rec_t s;
  rec_t d[];
  initial begin
    s.v = new[2];
    s.v[1] = 3;
    $display("%0d %0d", s.v.size(), s.v[1]);
    d = new[2];
    d[1].v = new[3];
    d[1].v[2] = 8;
    d = new[3](d);
    $display("%0d %0d %0d", d[0].v.size(), d[1].v.size(), d[2].v.size());
    $display("%0d", d[1].v[2]);
  end
endmodule
