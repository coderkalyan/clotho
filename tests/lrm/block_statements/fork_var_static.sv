// In a module a fork's variable is static by default: entering the fork again
// leaves its value alone. An automatic variable beside it does not change that.
module m;
  initial
    repeat (3)
      fork
        int n;
        automatic int a = 10;
        begin
          n++;
          a++;
          $display("static: %0d", n);
          $display("automatic: %0d", a);
        end
      join
endmodule
