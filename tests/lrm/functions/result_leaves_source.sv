// 13.4.1, 13.5, 6.21: a function's result is a copy of the value returned. Returning a
// variable that is still needed (an output or inout argument, a ref argument, a member or
// element of a local, a module variable, a class property, a local that a background
// process reads) leaves it as it was.
module top;
  typedef int queue_t [$];
  typedef struct { queue_t q; string s; } holder_t;

  queue_t r_q, o_q;
  string r_s, o_s, in_s;
  holder_t r_h, o_h, ref_h;
  queue_t shared = '{1, 2};

  class C;
    queue_t q = '{1, 2};
    function queue_t get();
      return q;
    endfunction
  endclass

  function automatic queue_t module_variable();
    return shared;
  endfunction

  function automatic queue_t out_queue(output queue_t o);
    o = '{1, 2};
    return o;
  endfunction

  function automatic string out_string(output string o);
    o = "a string too long to be stored inside the variable itself";
    return o;
  endfunction

  function automatic holder_t inout_struct(inout holder_t h);
    h.q.push_back(3);
    return h;
  endfunction

  function automatic holder_t ref_struct(ref holder_t h);
    return h;
  endfunction

  function automatic string input_string(input string s);
    return s;
  endfunction

  function automatic queue_t member_of_output(output holder_t h);
    h.q = '{4, 5, 6};
    h.s = "kept";
    return h.q;
  endfunction

  function automatic holder_t element_of_output(output holder_t a[2]);
    a[1].q = '{7};
    return a[1];
  endfunction

  function automatic queue_t static_local();
    static queue_t q;
    q.push_back(q.size());
    return q;
  endfunction

  function automatic queue_t read_later();
    queue_t q = '{8, 9};
    fork
      #1 $display("child %0d %0d", q.size(), q[1]);
    join_none
    return q;
  endfunction

  initial begin
    holder_t two[2];
    r_q = out_queue(o_q);
    r_q.push_back(0);
    $display("out queue %p %p", r_q, o_q);
    r_s = out_string(o_s);
    $display("out string %s / %s", r_s, o_s);
    o_h.q = '{1};
    o_h.s = "s";
    r_h = inout_struct(o_h);
    r_h.q.push_back(0);
    $display("inout struct %p %p", r_h, o_h);
    ref_h.q = '{2};
    ref_h.s = "ref";
    r_h = ref_struct(ref_h);
    r_h.q.push_back(0);
    $display("ref struct %p %p", r_h, ref_h);
    in_s = "another string too long to be stored inside the variable itself";
    r_s = input_string(in_s);
    $display("input string %s / %s", r_s, in_s);
    r_q = member_of_output(o_h);
    r_q.push_back(0);
    $display("member %p %p", r_q, o_h);
    r_h = element_of_output(two);
    r_h.q.push_back(0);
    $display("element %p %p", r_h.q, two[1].q);
    r_q = static_local();
    r_q = static_local();
    r_q.push_back(100);
    r_q = static_local();
    $display("static %p", r_q);
    r_q = module_variable();
    r_q.push_back(3);
    $display("module %p %p", r_q, shared);
    begin
      C c = new;
      r_q = c.get();
      r_q.push_back(3);
      $display("property %p %p", r_q, c.q);
    end
    r_q = read_later();
    r_q.push_back(0);
    #2 $display("forked %p", r_q);
  end
endmodule
