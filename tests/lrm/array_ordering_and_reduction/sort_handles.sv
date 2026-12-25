// 7.12.2: class handles ordered by a method's string and by a 64-bit unsigned property.
module top;
  class Entry;
    string name;
    time offset;
    function new(string n, time t);
      name = n;
      offset = t;
    endfunction
    function string full_name();
      return {"top.", name};
    endfunction
  endclass
  Entry q[$];
  function automatic void show(string label);
    $write("%s:", label);
    foreach (q[i]) $write(" %s", q[i].name);
    $display;
  endfunction
  initial begin
    Entry e;
    e = new("c", 30);
    q.push_back(e);
    e = new("a", 64'h8000_0000_0000_0000);
    q.push_back(e);
    e = new("b", 64'h1_0000_0005);
    q.push_back(e);
    q.sort() with (item.full_name());
    show("sort name");
    q.sort() with (item.offset);
    show("sort offset");
    q.rsort() with (item.offset);
    show("rsort offset");
    q.rsort() with (item.full_name());
    show("rsort name");
  end
endmodule
