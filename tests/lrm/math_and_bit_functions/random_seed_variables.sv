// 20.14.1, 20.14.2, 13.5: the new seed is written back to any kind of integral
// variable, and only to it.
module top;
  typedef struct {
    int other;
    int seed;
  } state_t;
  class holder;
    int seed;
  endclass
  state_t st;
  holder h;
  int q [$];
  int a [int];
  int r;
  function automatic void use_automatic();
    int seed;
    int value;
    seed = 1;
    value = $random(seed);
    $display("automatic %0d seed %0d", value, seed);
  endfunction
  initial begin
    st.other = 7;
    st.seed = 1;
    r = $random(st.seed);
    $display("struct member %0d seed %0d other %0d", r, st.seed, st.other);
    use_automatic();
    h = new;
    h.seed = 1;
    r = $random(h.seed);
    $display("class property %0d seed %0d", r, h.seed);
    q.push_back(7);
    q.push_back(1);
    q.push_back(9);
    r = $random(q[1]);
    $display("queue element %0d seed %0d others %0d %0d", r, q[1], q[0], q[2]);
    a[5] = 1;
    r = $random(a[5]);
    $display("associative element %0d seed %0d", r, a[5]);
  end
endmodule
