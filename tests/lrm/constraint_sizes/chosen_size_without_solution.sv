// a[3] would have to be above 3, which a 2-bit element cannot be. Size 4 is still
// chosen in a quarter of the calls, and those calls fail; no other size is tried.
module top;
  class C;
    rand bit [1:0] a[];
    constraint sizes { a.size() inside {[1:4]}; }
    constraint elements { foreach (a[i]) a[i] > i; }
  endclass

  // Failures and sizes 1 to 3 are each expected 1000 times with a standard
  // deviation of 27, so 800 to 1200 is more than 7 standard deviations on each side.
  C c;
  int count[5];  // 0 counts the calls that fail
  int violations;

  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) count[0]++;
      else if (c.a.size() < 1 || c.a.size() > 3) violations++;
      else begin
        count[c.a.size()]++;
        for (int i = 0; i < c.a.size(); i++) if (c.a[i] <= i) violations++;
      end
    end
    $display("violations=%0d", violations);
    for (int k = 0; k < 4; k++) begin
      if (k == 0) $write("failures: ");
      else $write("size %0d: ", k);
      if (count[k] > 800 && count[k] < 1200) $display("ok");
      else $display("%0d, not about 1000", count[k]);
    end
  end
endmodule
