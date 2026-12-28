// The only solution has sizes 1, 3 and 4. b's size waits for a's elements, and c's is
// related to b's, so it cannot be chosen before b's is: every call succeeds (LRM 18.5.7.1,
// 18.6.3).
module top;
  class C;
    rand bit [3:0] a[], b[], c[];
    constraint k {
      a.size() == 1;
      a[0] == 3;
      b.size() == a[0];
      c.size() == b.size() + 1;
      c.size() < 10;
    }
  endclass

  C o;
  int good;

  initial begin
    o = new;
    repeat (100) begin
      o.a.delete();
      o.b.delete();
      o.c.delete();
      if (o.randomize() == 1 && o.a.size() == 1 && o.b.size() == 3 && o.c.size() == 4) good++;
    end
    $display("good=%0d", good);
  end
endmodule
