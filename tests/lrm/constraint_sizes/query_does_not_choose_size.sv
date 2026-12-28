// $bits(a) does not constrain the size. Each size from 1 to 4 is chosen with the
// probability 1/4, and only size 2 gives 16 bits. The other calls fail and the
// array keeps its size. If the query took part in the choice, no call would fail.
module top;
  class C;
    rand bit [7:0] a[];
    constraint sizes { a.size() inside {[1:4]}; }
    constraint query { $bits(a) == 16; }
  endclass

  // 1000 calls are expected to succeed with a standard deviation of 27, so 800 to
  // 1200 is more than 7 standard deviations on each side.
  C c;
  int successes, wrong_size, resized, old_size;

  initial begin
    c = new;
    c.a = new[3];
    repeat (4000) begin
      old_size = c.a.size();
      if (c.randomize() == 1) begin
        successes++;
        if (c.a.size() != 2) wrong_size++;
      end
      else if (c.a.size() != old_size) resized++;
    end
    $display("success: wrong_size=%0d", wrong_size);
    $display("failure: resized=%0d", resized);
    if (successes > 800 && successes < 1200) $display("successes: ok");
    else $display("successes: %0d, not about 1000", successes);
  end
endmodule
