// 9.4.2.2: only identifiers that appear in nothing but timing controls are left
// out. Here i is also read, so it is waited for.
module top;
  int i = 0, kid = 0;

  always @* begin
    $display("started at %0d", $time);
    @(i) kid = i;
    $display("finished at %0d", $time);
  end

  initial begin
    #1 i = 1;
    #1 i = 2;
    #1 i = 3;
  end
endmodule
