// A constraint that relates an element of an array to its size holds for the size
// that the array has after the call. A separate constraint limits that size.
module top;
  class C;
    rand int a[];
    constraint range { a.size() inside {[1:4]}; }
    constraint relation { a[0] == a.size(); }
  endclass

  C c;
  int fails, out_of_range, violations;

  initial begin
    c = new;
    c.a = new[7];
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.a.size() < 1 || c.a.size() > 4) out_of_range++;
      else if (c.a[0] != c.a.size()) violations++;
    end
    $display("fails=%0d out_of_range=%0d violations=%0d", fails, out_of_range, violations);
  end
endmodule
