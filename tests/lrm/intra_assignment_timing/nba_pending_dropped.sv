// 9.4.5, 9.6.2: a pending nonblocking update of a string or a container belongs to no process, so
// disabling the block that made it does not cancel it. One whose event never occurs writes
// nothing, and one still pending at $finish does not either.
module top;
  logic clk = 0;
  event never_fires, both_a, both_b;
  string s = "start", t = "0123456789012345678901234567890123456789";
  int q [$] = '{0}, r [$] = '{1, 2};

  initial begin : maker
    s <= #2 t;
    q <= @(posedge clk) r;
    #10;
  end

  initial begin
    #1 disable maker;
    #2 $display("%s %p", s, q);
    clk = 1;
    #1 $display("%p", q);
    s <= @never_fires "no";
    q <= repeat (2) @never_fires r;
    begin
      event alias_of;
      alias_of = both_a;
      alias_of = both_b;
      s <= @alias_of "other";
    end
    #1 -> both_a;
    #1 $display("%s %p", s, q);
    -> both_b;
    #1 $display("%s", s);
    s <= #100 "later";
    q <= #100 r;
    s <= "not yet";
    $finish;
  end
  final $display("%s %p", s, q);
endmodule
