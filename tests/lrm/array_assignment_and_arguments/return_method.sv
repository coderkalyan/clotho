module top;
  typedef int dynamic_t [];
  int calls;
  int n;
  int d [];
  function automatic dynamic_t longer(int v []);
    calls++;
    return {v, 0};
  endfunction
  initial begin
    d = '{1, 2, 3};
    n = longer(d).size();
    $display("size %0d, calls %0d", n, calls);
    void'(longer(d));
    $display("size %0d, calls %0d", d.size(), calls);
    $finish;
  end
endmodule
