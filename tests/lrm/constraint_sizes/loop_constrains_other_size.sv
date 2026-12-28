// The loop over a constrains the size of b, so the order is: size of a, size of b,
// elements. The indices 0 to 2 are excluded, which leaves the sizes 3 and 4 for b.
// Both arrays start empty.
module top;
  class C;
    rand bit [7:0] a[], b[];
    constraint sizes { a.size() == 3; b.size() < 5; }
    constraint relation { foreach (a[i]) b.size() != i; }
  endclass

  C c;
  bit [5:0] sizes;  // bit 5 is set for all sizes above 4
  int fails, wrong_size;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.a.size() != 3) wrong_size++;
      if (c.b.size() < 5) sizes[c.b.size()] = 1;
      else sizes[5] = 1;
    end
    $display("fails=%0d wrong_size=%0d b sizes=%b", fails, wrong_size, sizes);
  end
endmodule
