// A variable missing from the argument list is a state variable for that call.
module top;
  class C;
    rand bit [2:0] x, y;
    int q[$] = {1, 3};
    constraint c { foreach (q[i]) x >= y + q[i]; }
  endclass

  C c;
  bit [7:0] seen_x, seen_y;
  int fails;

  initial begin
    c = new;

    c.y = 2;
    repeat (400) begin
      if (c.randomize(x) != 1) fails++;
      seen_x[c.x] = 1;
      seen_y[c.y] = 1;
    end
    $display("randomize(x) fails=%0d x=%b y=%b", fails, seen_x, seen_y);

    c.x = 4;
    seen_x = 0;
    seen_y = 0;
    fails = 0;
    repeat (400) begin
      if (c.randomize(y) != 1) fails++;
      seen_x[c.x] = 1;
      seen_y[c.y] = 1;
    end
    $display("randomize(y) fails=%0d x=%b y=%b", fails, seen_x, seen_y);
  end
endmodule
