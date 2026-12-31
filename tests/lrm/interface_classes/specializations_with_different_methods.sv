// 8.25, 8.26: specializations of one interface class are different types, and what they inherit
// can depend on the parameter. A class that implements two of them has the methods of both.
class Req;
  interface class Api; pure virtual function int send(); endclass
endclass
class Rsp;
  interface class Api;
    pure virtual function int recv();
    pure virtual task later(output int o);
  endclass
endclass

class Port #(type T = Req);
  typedef T::Api Api;
  interface class Handler extends Api; endclass
endclass

class Base implements Port#(Req)::Handler;
  virtual function int send(); return 1; endfunction
endclass
class Agent extends Base implements Port#(Rsp)::Handler;
  virtual function int recv(); return 2; endfunction
  virtual task later(output int o); #1 o = 3; endtask
endclass

module top;
  Agent a = new;
  Port#(Req)::Handler q;
  Port#(Rsp)::Handler r;
  int o;
  initial begin
    q = a;
    r = a;
    r.later(o);
    $display("%0d %0d %0d", q.send(), r.recv(), o);
  end
endmodule
