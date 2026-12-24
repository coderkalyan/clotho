// 13.4.2, 23.6: functions that call each other stay in their own instance: each
// counts its calls in the variable of that instance. The instances have no
// parameters, so that a tool may compile them as one module.
module sub;
  int k;
  int calls;
  int r1, r2;

  function automatic int even(int n);
    calls++;
    if (n == 0) return 1;
    return odd(n - 1);
  endfunction

  function automatic int odd(int n);
    calls++;
    if (n == 0) return 0;
    return even(n - 1);
  endfunction

  initial begin
    #1;
    r1 = even(k);
    r2 = odd(k);
    #k $display("k=%0d even %0d odd %0d calls %0d", k, r1, r2, calls);
  end
endmodule

module top;
  sub a();
  sub b();

  initial begin
    a.k = 4;
    b.k = 7;
  end
endmodule
