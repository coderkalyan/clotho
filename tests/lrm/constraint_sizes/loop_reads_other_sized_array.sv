// The loop over a also refers to elements of b. Both arrays start empty, and both
// have their new size before the loop is applied.
module top;
  class C;
    rand bit [1:0] a[], b[];
    constraint sizes { a.size() inside {[1:3]}; b.size() == a.size(); }
    constraint elements { foreach (a[i]) b[i] > a[i]; }
  endclass

  C c;
  bit [4:0] sizes;  // bit 4 is set for all sizes above 3
  int fails, violations;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.b.size() != c.a.size()) violations++;
      else for (int i = 0; i < c.a.size(); i++) if (c.b[i] <= c.a[i]) violations++;
      if (c.a.size() < 4) sizes[c.a.size()] = 1;
      else sizes[4] = 1;
    end
    $display("fails=%0d violations=%0d sizes=%b", fails, violations, sizes);
  end
endmodule
