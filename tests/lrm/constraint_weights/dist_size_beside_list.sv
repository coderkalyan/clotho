// A distribution chosen with an array size is kept to the next solve also where a list over the
// array puts a different number of parts in front of the class's in each call (LRM 18.5.3, 18.5.7).
module t;
  class C;
    rand byte d[];
    rand int x;
    constraint c { d.size() inside {[1:4]}; x dist { 100 := 1, d.size() := 1 }; }
  endclass
  initial begin
    C obj = new;
    int same = 0, bad = 0, n[5];
    repeat (4000) begin
      obj.d = new[$urandom_range(0, 6)];
      if (!obj.randomize() with { d.sum() != 1; }) bad++;
      if (obj.x == obj.d.size()) same++; else if (obj.x != 100) bad++;
      n[obj.d.size()]++;
    end
    $display("bad %0d half %0d", bad, same > 1800 && same < 2200);
  end
endmodule
