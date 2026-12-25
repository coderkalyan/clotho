module test;
  typedef struct packed { int p; int q; } pair_t;
  int calls;
  bit zero = 1'b0;
  int r;

  function pair_t fetch();
    calls = calls + 1;
    return '{1, 2};
  endfunction

  initial begin
    calls = 0;
    if (fetch() matches '{.a, .b}) $display("if %0d %0d calls %0d", a, b, calls);
    else $display("if: no match");
    calls = 0;
    r = fetch() matches '{.a, .b} ? a + b : 0;
    $display("conditional %0d calls %0d", r, calls);
    calls = 0;
    if (zero &&& fetch() matches '{.a, .b}) $display("skipped if: taken");
    r = zero &&& fetch() matches '{.a, .b} ? a : 9;
    $display("skipped %0d calls %0d", r, calls);
  end
endmodule
