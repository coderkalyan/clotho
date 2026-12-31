// A foreach and a reduction inside it both follow the size chosen in the call, and the with
// expression can compare two random elements (18.5.7.1, 18.5.7.2). Each value occurs once.
module t;
  class C;
    rand bit [1:0] d[];
    constraint size { d.size() inside {[1:4]}; }
    constraint once { foreach (d[i]) d.sum() with (int'(item == d[i])) == 1; }
  endclass

  C c;
  bit failed, repeated;
  bit seen[8];

  initial begin
    c = new;
    repeat (2000) begin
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
