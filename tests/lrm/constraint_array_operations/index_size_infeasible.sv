// The size is chosen before a random index into the array is solved (18.4, and a ruling that
// extends the order of 18.5.7.1 to a random index). With size 0 no index is left and the call
// returns 0.
module t;
  class C;
    rand bit [1:0] i;
    rand bit [2:0] d[];
    constraint size { d.size() inside {[0:3]}; }
    constraint c { d[i] != 5; }
  endclass

  C c;
  bit fails;
  bit seen[8];

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails = 1;
      else if (c.d.size() < 8) seen[c.d.size()] = 1;
    end
    $display("fails: %0d", fails);
    $write("sizes of successful calls:");
    foreach (seen[k]) if (seen[k]) $write(" %0d", k);
    $write("\n");
  end
endmodule
