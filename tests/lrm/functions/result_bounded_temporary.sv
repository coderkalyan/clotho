// 7.10.5, 13.4.1: a result with a smaller bound than the queue returned drops the elements
// beyond the bound, whether that queue is a local, a call's result or a popped element.
module top;
  typedef int any_t [$];
  typedef int two_t [$:1];

  any_t r;  // unbounded, so that it shows how many elements a result held

  function automatic any_t three();
    any_t u = '{4, 5, 6};
    return u;
  endfunction

  function automatic two_t of_local();
    any_t u = '{1, 2, 3};
    return u;
  endfunction

  function automatic two_t of_call();
    return three();
  endfunction

  function automatic two_t of_pop();
    any_t q [$];
    q.push_back('{7, 8, 9});
    return q.pop_back();
  endfunction

  initial begin
    r = of_local();
    $display("%p", r);
    r = of_call();
    $display("%p", r);
    r = of_pop();
    $display("%p", r);
  end
endmodule
