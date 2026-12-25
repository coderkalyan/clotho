// 7.10, 6.21: an automatic queue without an initial value is the empty queue on
// each entry to its scope: a function, the body of a loop, or as a struct member.
module top;
  typedef struct {
    int n;
    int list[$];
  } rec_t;

  function automatic int in_function(int v);
    int q[$];
    q.push_back(v);
    return q.size();
  endfunction

  function automatic int in_struct(int v);
    rec_t r;
    r.list.push_back(v);
    return r.list.size();
  endfunction

  initial begin
    for (int i = 0; i < 3; i++) $display("function %0d", in_function(i));
    for (int i = 0; i < 3; i++) $display("struct %0d", in_struct(i));
    for (int i = 0; i < 3; i++) begin
      automatic int q[$];
      q.push_back(i);
      $display("loop %0d: %0d", q.size(), q[0]);
    end
  end
endmodule
