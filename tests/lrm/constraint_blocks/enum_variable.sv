// An enum variable read only in the loop body still takes named values only.
module top;
  typedef enum bit [3:0] {A = 1, B = 4, C = 6, D = 9} letter_t;

  class Pick;
    rand letter_t e;
    letter_t used[$] = {B, D};
    constraint c { foreach (used[i]) e != used[i]; }
  endclass

  Pick p;
  bit [15:0] seen;
  int fails;

  initial begin
    p = new;
    repeat (400) begin
      if (p.randomize() != 1) fails++;
      seen[p.e] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
