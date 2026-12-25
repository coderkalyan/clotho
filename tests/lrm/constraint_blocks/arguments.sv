// The arguments of randomize() are the only random variables of the call, whether they are
// declared rand or not. The others are state variables, and later calls are not affected
// (18.11).
module t;
  class C;
    rand bit [2:0] x, y;
    bit [2:0] v;
    constraint c { x < v; v < y; }
  endclass

  C c;
  bit seen_x[8], seen_v[8];
  bit x_ok, v_ok, plain_ok;

  initial begin
    c = new;
    x_ok = 1;
    v_ok = 1;
    plain_ok = 1;

    c.x = 1;
    c.v = 3;
    c.y = 5;
    repeat (1000) begin
      if (c.randomize(x) != 1 || c.v != 3 || c.y != 5) x_ok = 0;
      seen_x[c.x] = 1;
    end
    $write("randomize(x) keeps v and y: %0d, x:", x_ok);
    foreach (seen_x[i]) if (seen_x[i]) $write(" %0d", i);
    $write("\n");

    c.x = 1;
    repeat (1000) begin
      if (c.randomize(v) != 1 || c.x != 1 || c.y != 5) v_ok = 0;
      seen_v[c.v] = 1;
    end
    $write("randomize(v) keeps x and y: %0d, v:", v_ok);
    foreach (seen_v[i]) if (seen_v[i]) $write(" %0d", i);
    $write("\n");

    c.v = 3;
    repeat (100) if (c.randomize() != 1 || c.v != 3 || c.x >= 3 || c.y <= 3) plain_ok = 0;
    $display("randomize() keeps v: %0d", plain_ok);
  end
endmodule
