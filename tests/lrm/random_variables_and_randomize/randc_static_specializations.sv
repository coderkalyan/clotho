// 18.4.2, 18.6.3, 8.25: each static randc variable has its own sequence, two of
// one class and those of two specializations of it, so 16 calls take all 16 values
// of each.
class Item #(int N = 0);
  static randc bit [3:0] id, tag;
endclass

class Box;
  rand Item #(1) a = new, b = new;
  rand Item #(2) c = new;
endclass

module top;
  Box x = new;
  bit [15:0] id1, tag1, id2, tag2;
  int ok;

  initial begin
    repeat (16) begin
      ok += x.randomize();
      id1[Item#(1)::id] = 1;
      tag1[Item#(1)::tag] = 1;
      id2[Item#(2)::id] = 1;
      tag2[Item#(2)::tag] = 1;
    end
    $display("ok=%0d %h %h %h %h", ok, id1, tag1, id2, tag2);
  end
endmodule
