// In a foreach, element i of one random array is the index for element i of another (18.5.7.1).
// The call chooses the size of both arrays before their elements (18.4). Each index is limited to
// t (ruling).
module t;
  class C;
    rand bit [2:0] a[];
    rand bit [1:0] y[];
    bit [2:0] t[3] = '{4, 5, 6};
    constraint size { a.size() inside {[1:3]}; y.size() == a.size(); }
    constraint c { foreach (a[i]) a[i] == t[y[i]]; }
  endclass

  C c;
  bit failed, wrong;
  bit seen_size[4], seen_y[4];

  initial begin
    c = new;
    repeat (500) begin
      c.a = new[5];
      c.y = new[2];
      if (c.randomize() != 1) failed = 1;
      if (c.a.size() != c.y.size() || c.a.size() > 3) wrong = 1;
      else begin
        seen_size[c.a.size()] = 1;
        for (int i = 0; i < c.a.size(); i++) begin
          if (c.a[i] != c.y[i] + 4) wrong = 1;
          seen_y[c.y[i]] = 1;
        end
      end
    end
    $display("failed: %0d", failed);
    $display("wrong: %0d", wrong);
    $write("sizes:");
    foreach (seen_size[j]) if (seen_size[j]) $write(" %0d", j);
    $write("\ny:");
    foreach (seen_y[j]) if (seen_y[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
