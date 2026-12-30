// 6.24.3, 7.5.1, 7.10.2: a cast gives a value of its casting type. Returned from a function of
// the other kind of container, or passed to a formal of it, the elements are assigned to that
// kind.
module top;
  typedef int iq [$];
  typedef int id [];
  iq q;
  id d;
  function automatic iq queue_of_dynamic();
    return id'(64'h0000000100000002);
  endfunction
  function automatic id dynamic_of_queue();
    return iq'(64'h0000000100000002);
  endfunction
  function automatic void show(iq a, id b);
    $display("%p %p", a, b);
  endfunction
  initial begin
    q = queue_of_dynamic();
    d = dynamic_of_queue();
    $display("%p %p", q, d);
    q.push_back(3);
    $display("%p %0d", q, q.size());
    $display("%p %p", queue_of_dynamic(), dynamic_of_queue());
    show(id'(64'h0000000300000004), iq'(64'h0000000300000004));
  end
endmodule
