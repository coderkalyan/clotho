// 18.5.8 a), 18.4.2: the active random objects are a set, so an object that
// several elements refer to is randomized once per call. Its randc variable
// then goes through all four values in every four calls.
module top;
  class Leaf;
    randc bit [1:0] r;
  endclass

  class C;
    rand Leaf h[];
    rand Leaf q[$];
  endclass

  C p = new;
  Leaf a = new;
  int oks, complete;
  bit [3:0] seen;

  initial begin
    p.h = '{a, a};
    p.q.push_back(a);
    repeat (32) begin
      seen = 0;
      repeat (4) begin
        oks += p.randomize();
        seen[a.r] = 1;
      end
      if (seen == 4'b1111) complete++;
    end
    $display("oks=%0d complete=%0d", oks, complete);
  end
endmodule
