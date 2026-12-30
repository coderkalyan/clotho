// b starts empty and gets two elements. Only then does b[0] exist, and the size of
// a is chosen with it. Its range limits that size, and no call fails.
module top;
  class C;
    rand bit [3:0] b[];
    rand bit [7:0] a[];
    constraint size_b { b.size() == 2; }
    constraint range { b[0] inside {[1:3]}; }
    constraint size_a { a.size() == b[0]; }
  endclass

  C c;
  bit [4:0] sizes;  // bit 4 is set for all sizes above 3
  int fails, wrong_size;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.b.size() != 2) wrong_size++;
      else if (c.a.size() != c.b[0]) wrong_size++;
      if (c.a.size() < 4) sizes[c.a.size()] = 1;
      else sizes[4] = 1;
    end
    $display("fails=%0d wrong_size=%0d sizes=%b", fails, wrong_size, sizes);
  end
endmodule
