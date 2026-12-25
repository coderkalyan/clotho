// 13.4.3: a constant function may call any built-in method on a local variable,
// including those that change it.
module top;
  function int f();
    int q[$];
    q.push_back(3);
    q.push_back(4);
    q.push_front(1);
    void'(q.pop_back());
    return q.size() * 10 + q[1];
  endfunction

  localparam int P = f();

  initial $display("%0d", P);
endmodule
