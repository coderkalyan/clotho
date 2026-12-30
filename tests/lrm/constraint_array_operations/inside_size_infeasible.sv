// The size is chosen before inside over the array is solved (18.4, and a ruling that extends
// the order of 18.5.7.1 to inside). With size 0 the set is empty and the call returns 0.
module t;
  class C;
    rand bit [1:0] x;
    rand bit [1:0] d[];
    constraint size { d.size() inside {[0:3]}; }
    constraint c { x inside {d}; }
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
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
