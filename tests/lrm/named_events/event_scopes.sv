// 15.5.1, 23.6, 25.10, 26.2: an event declared in a package, an interface or
// another instance is the same event wherever it is named.
package p;
   event pe;
endpackage

interface ifc;
   event ie;
endinterface

module leaf(ifc i);
   import p::*;
   event le;
   initial @pe $display("package: %0d", $time);
   initial @(i.ie) $display("interface: %0d", $time);
   initial @le $display("instance: %0d", $time);
endmodule

module t;
   import p::*;
   ifc i();
   leaf u(i);
   initial begin
      #1 -> pe;
      #1 -> i.ie;
      #1 ->> u.le;
   end
endmodule
