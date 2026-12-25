// 7.7, 13.5, 7.10: a queue of structs passed by value is a copy, and an inout argument
// brings an added element back.
module top;
  typedef struct {
    int a;
    int b;
  } pair_t;

  pair_t src[$];
  int sum;

  function automatic int total(pair_t f[$]);
    int s;
    s = 0;
    for (int i = 0; i < f.size(); i++) s += f[i].a;
    f[0].a = 50;
    return s;
  endfunction

  task automatic append(inout pair_t f[$]);
    pair_t e;
    e.a = 100;
    e.b = 7;
    f.push_back(e);
  endtask

  initial begin
    src.push_back('{5, 1});
    src.push_back('{6, 2});
    sum = total(src);
    $display("input: total %0d, actual %0d %0d", sum, src[0].a, src[0].b);
    append(src);
    $display("inout: %0d: %0d %0d", src.size(), src[2].a, src[2].b);
  end
endmodule
