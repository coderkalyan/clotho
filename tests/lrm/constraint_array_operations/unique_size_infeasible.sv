// The size is chosen before a unique group over the array is solved (18.4, and a ruling that
// extends the order of 18.5.7.1 to unique). More than 4 elements of 2 bits cannot all differ,
// so the call returns 0 when it chooses such a size.
module t;
  class C;
    rand bit [1:0] d[];
    constraint size { d.size() inside {[0:8]}; }
    constraint u { unique {d}; }
  endclass

  C c;
  bit fails;
  bit seen[16];

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) fails = 1;
      else if (c.d.size() < 16) seen[c.d.size()] = 1;
    end
    $display("fails: %0d", fails);
    $write("sizes of successful calls:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
