// 11.2.2, 11.4.5: structures with dynamically sized members are compared by the
// contents of those members. Another size or key is a known difference, also
// beside an unknown element.
module t;
  typedef struct {
    int         d[];
    logic [3:0] q[$];
    int         m[string];
  } st;
  st x, y;

  initial begin
    x.d = new[2];
    x.d[1] = 1;
    x.q.push_back(4'd2);
    x.m["k"] = 3;
    y = x;
    $display("equal %b %b", x == y, x != y);
    y.q.push_back(4'd0);
    $display("queue size %b %b", x == y, x != y);
    y = x;
    y.d = new[3](x.d);
    $display("dynamic array size %b %b", x == y, x != y);
    y = x;
    y.m.delete("k");
    y.m["j"] = 3;
    $display("key %b %b", x == y, x != y);
    x.q[0] = 4'bxxxx;
    y = x;
    y.q.push_back(4'd0);
    $display("size and unknown %b %b", x == y, x != y);
  end
endmodule
