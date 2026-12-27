// 7.10.5, 13.4.1, 13.5: returning an output argument into a result with a smaller bound
// drops elements from the result alone: the argument is copied out whole.
module top;
  typedef int any_t [$];
  typedef int two_t [$:1];

  any_t kept;
  any_t r;  // unbounded, so that it shows how many elements the result held

  function automatic two_t first_two(output any_t o);
    o = '{1, 2, 3};
    return o;
  endfunction

  initial begin
    r = first_two(kept);
    $display("%p %p", r, kept);
  end
endmodule
