// A unique group over a whole dynamic array has the elements of the size chosen in the call.
// With fewer than two elements it has no effect (18.5.4, 18.4).
module t;
  class C;
    rand bit [1:0] d[];
    constraint size { d.size() inside {[0:4]}; }
    constraint u { unique {d}; }
  endclass

  C c;
  bit failed, repeated;
  bit seen[8];

  initial begin
    c = new;
    c.d = new[6];
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < c.d.size(); i++)
        for (int j = 0; j < i; j++) if (c.d[i] == c.d[j]) repeated = 1;
      if (c.d.size() < 8) seen[c.d.size()] = 1;
    end
    $display("failed: %0d", failed);
    $display("repeated value: %0d", repeated);
    $write("sizes:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
