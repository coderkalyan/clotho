// The parent resumes once, when the first process ends; the others keep running.
// The declaration is not a process, and the end of b does not cut #12 short.
module m;
  initial begin
    #10;
    fork
      automatic int d = 5;
      #20 $display("%0d: c", $time);
      #d $display("%0d: a", $time);
      #10 $display("%0d: b", $time);
    join_any
    $display("%0d: after", $time);
    #12 $display("%0d: end", $time);
  end
endmodule
