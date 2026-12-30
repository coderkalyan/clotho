// a[0] == 0 does not influence the size. In a quarter of the calls the size is 0;
// a[0] is then an evaluation error and the call fails. If the read returned 0, or
// size 0 were avoided, no call would fail.
module top;
  class C;
    rand int a[];
    constraint sizes { a.size() inside {[0:3]}; }
    constraint first { a[0] == 0; }
  endclass

  // Failures and sizes 1 to 3 are each expected 500 times with a standard deviation
  // of 19, so 350 to 650 is more than 7 standard deviations on each side.
  C c;
  int count[4];  // 0 counts the calls that fail
  int violations;

  initial begin
    c = new;
    repeat (2000) begin
      if (c.randomize() != 1) count[0]++;
      else if (c.a.size() < 1 || c.a.size() > 3) violations++;
      else begin
        count[c.a.size()]++;
        if (c.a[0] != 0) violations++;
      end
    end
    $display("violations=%0d", violations);
    for (int k = 0; k < 4; k++) begin
      if (k == 0) $write("failures: ");
      else $write("size %0d: ", k);
      if (count[k] > 350 && count[k] < 650) $display("ok");
      else $display("%0d, not about 500", count[k]);
    end
  end
endmodule
