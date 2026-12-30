// Nothing but the size decides these predicates, so both use it (LRM 18.4): the size of
// each queue is chosen from all those its bound allows.
module top;
  class C;
    rand bit [7:0] a[$:2];
    rand bit [7:0] b[$:2];
    rand bit [3:0] n;
    constraint k { a.size() > 1 -> n == 1; b.size() >= 0; }
  endclass

  C c;
  bit [3:0] as, bs;
  int fails, wrong;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      as[c.a.size()] = 1;
      bs[c.b.size()] = 1;
      if (c.a.size() > 1 && c.n != 1) wrong++;
    end
    $display("fails=%0d wrong=%0d a=%b b=%b", fails, wrong, as, bs);
  end
endmodule
